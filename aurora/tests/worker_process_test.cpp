#include "../worker_process.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <cstdio>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#define MFD_ALLOW_SEALING 0x0002U
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#define F_GET_SEALS 1034
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif

static bool run(const QString &program, const QStringList &arguments, int expectedExit,
                QProcess::ExitStatus expectedStatus, const QByteArray &output = QByteArray(),
                const QByteArray &diagnostic = QByteArray(), bool missing = false,
                bool exitUnavailable = false, int inheritedFd = -1)
{
    WorkerProcess process;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool completed = false;
    bool failedToStart = false;
    int exitCode = -2;
    QProcess::ExitStatus exitStatus = QProcess::CrashExit;
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&process, &WorkerProcess::finished, &loop,
                     [&](int code, QProcess::ExitStatus status) {
        exitCode = code;
        exitStatus = status;
        completed = true;
        loop.quit();
    });
    QObject::connect(&process, &WorkerProcess::errorOccurred, &loop,
                     [&](QProcess::ProcessError error) {
        failedToStart = error == QProcess::FailedToStart;
        loop.quit();
    });
    process.start(program, arguments, inheritedFd);
    timeout.start(5000);
    loop.exec();
    if (!timeout.isActive() || process.state() != QProcess::NotRunning) return false;
    if (missing) return failedToStart && !completed && !process.errorString().isEmpty();
    return completed && !failedToStart && exitCode == expectedExit && exitStatus == expectedStatus &&
           process.readAllStandardOutput() == output && process.readAllStandardError() == diagnostic &&
           (!exitUnavailable || !process.errorString().isEmpty());
}

static bool killAndRestart()
{
    WorkerProcess process;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    int stage = 0;
    bool success = false;
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&process, &WorkerProcess::finished, &loop,
                     [&](int code, QProcess::ExitStatus status) {
        if (stage == 0 && code == -1 && status == QProcess::CrashExit) {
            stage = 1;
            process.start(QStringLiteral("/bin/true"), {});
        } else {
            success = stage == 1 && code == 0 && status == QProcess::NormalExit;
            loop.quit();
        }
    });
    process.start(QStringLiteral("/bin/sleep"), {QStringLiteral("10")});
    QTimer::singleShot(100, &process, [&process]() { process.kill(); });
    timeout.start(5000);
    loop.exec();
    return timeout.isActive() && success && process.state() == QProcess::NotRunning;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--read-fd"))) {
        bool ok = false;
        const int fd = app.arguments().last().toInt(&ok);
        char buffer[8];
        const ssize_t count = ok ? ::read(fd, buffer, sizeof(buffer)) : -1;
        const int seals = ok ? ::fcntl(fd, F_GET_SEALS) : -1;
        const int required = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
        return count == 8 && seals >= 0 && (seals & required) == required &&
               ::write(STDOUT_FILENO, buffer, sizeof(buffer)) == count ? 0 : 1;
    }
    if (app.arguments().contains(QStringLiteral("--large-output"))) {
        const QByteArray output(4096, 'o');
        const QByteArray diagnostic(4096, 'e');
        for (int i = 0; i < 64; ++i) {
            if (::write(STDOUT_FILENO, output.constData(), size_t(output.size())) != output.size() ||
                ::write(STDERR_FILENO, diagnostic.constData(), size_t(diagnostic.size())) != diagnostic.size())
                return 1;
        }
        return 0;
    }
    QProcess initializeQt;
    initializeQt.start(QStringLiteral("/bin/true"));
    if (!initializeQt.waitForFinished(5000) || initializeQt.exitCode() != 0) return 1;

    struct sigaction action = {}, previous = {};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGCHLD, &action, &previous) != 0) return 2;
    const QString shell = QStringLiteral("/bin/sh");
#if defined(SYS_memfd_create)
    const int snapshot = int(::syscall(SYS_memfd_create, "worker-snapshot", MFD_CLOEXEC | MFD_ALLOW_SEALING));
#else
    const int snapshot = -1;
#endif
    const int seals = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    if (snapshot < 0 || ::write(snapshot, "snapshot", 8) != 8 ||
        ::lseek(snapshot, 0, SEEK_SET) != 0 || ::fcntl(snapshot, F_ADD_SEALS, seals) != 0) return 1;
    const bool success =
        run(shell, {QStringLiteral("-c"), QStringLiteral("printf result; printf warning >&2")},
            0, QProcess::NormalExit, "result", "warning") &&
        run(shell, {QStringLiteral("-c"), QStringLiteral("exit 7")}, 7, QProcess::NormalExit) &&
        run(shell, {QStringLiteral("-c"), QStringLiteral("kill -KILL $$")}, -1, QProcess::CrashExit) &&
        run(app.applicationFilePath(), {QStringLiteral("--large-output")}, 0, QProcess::NormalExit,
            QByteArray(262144, 'o'), QByteArray(262144, 'e')) &&
        run(app.applicationFilePath(), {QStringLiteral("--read-fd"), QString::number(snapshot)},
            0, QProcess::NormalExit, "snapshot", {}, false, false, snapshot) &&
        run(shell, {QStringLiteral("-c"), QStringLiteral("exit 0")},
            -1, QProcess::CrashExit, {}, {}, true, false, STDIN_FILENO) &&
        run(QStringLiteral("/no/such/worker"), {}, -1, QProcess::CrashExit, {}, {}, true) &&
        killAndRestart();
    ::close(snapshot);
    action.sa_handler = SIG_IGN;
    const bool ignoreSet = sigaction(SIGCHLD, &action, nullptr) == 0;
    const bool unavailable = ignoreSet &&
        run(QStringLiteral("/bin/true"), {}, -1, QProcess::CrashExit, {}, {}, false, true);
    if (sigaction(SIGCHLD, &previous, nullptr) != 0 || !success || !unavailable) return 3;
    if (!run(shell, {QStringLiteral("-c"), QStringLiteral("exit 0")}, 0, QProcess::NormalExit)) return 4;
    std::puts("worker process test passed");
    return 0;
}
