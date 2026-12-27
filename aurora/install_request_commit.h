#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_INSTALL_REQUEST_COMMIT_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_INSTALL_REQUEST_COMMIT_H

#include <QThread>
#include <QString>
#include <atomic>
#include <functional>

// Stages an immutable snapshot into an unnamed file off the UI thread.
// Commit is called only after confirmation and while the sender is live.
// The caller must keep this object alive until commit finishes.
// A filesystem without O_TMPFILE fails closed.
class InstallRequestCommit : public QThread
{
public:
    InstallRequestCommit(const QString &source, const QString &root, const QString &package,
                         bool allowUpdate = false);
    ~InstallRequestCommit() override;
    void cancel();
    bool commit(QString *error, bool *versionRejected = nullptr, bool *standaloneRequired = nullptr);
    bool prepareStandaloneUpdate(QString *error, bool *versionRejected = nullptr,
                                 const QString &rpmPath = QString(),
                                 const QString &splitDirectory = QString(),
                                 const QString &expansionDirectory = QString(), int expansionCount = 0);
    static bool cancelStandaloneUpdateBeforeHandoff(const QString &root, const QString &package, QString *error);
    static bool finishStandaloneUpdate(
        const QString &root, const QString &package, QString *error,
        const std::function<bool(const QString &, const QString &, QString *, bool *)> &confirm = {},
        bool *retryLater = nullptr);
    QString error() const { return m_error; }
    void setUpdateGuard(const std::function<bool(const QString &, const QString &, QString *, bool *)> &guard) { m_updateGuard = guard; }
    void setPrepareGuard(const std::function<bool(const QString &, const QString &, QString *, bool *)> &guard) { m_prepareGuard = guard; }

protected:
    void run() override;

private:
    QString m_source, m_root, m_package, m_error;
    std::atomic<bool> m_canceled;
    int m_file;
    int m_rootFd;
    bool m_allowUpdate;
    std::function<bool(const QString &, const QString &, QString *, bool *)> m_updateGuard;
    std::function<bool(const QString &, const QString &, QString *, bool *)> m_prepareGuard;
};

#endif
