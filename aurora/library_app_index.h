#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_LIBRARY_APP_INDEX_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_LIBRARY_APP_INDEX_H

#include <QThread>
#include <QString>

class LibraryAppIndex : public QThread
{
public:
    explicit LibraryAppIndex(const QString &root, const QString &sharedRoot = QString())
        : m_root(root), m_sharedRoot(sharedRoot) {}
    static bool copyDescriptions(const QString &sharedRoot, const QString &destination,
                                 const QString &list, QString *error);
    QString contents;
    QString error;

protected:
    void run() override;

private:
    QString m_root;
    QString m_sharedRoot;
};

#endif
