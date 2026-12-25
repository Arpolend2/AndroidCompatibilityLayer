#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_ERROR_LOG_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_ERROR_LOG_H

#include <QString>

namespace ErrorLog {
bool initialize(const QString &application, QString *error, const QString &sharedRoot = QString());
void setApplicationName(const QString &application);
void record(const QString &source, const QString &message, bool error);
QString displayText();
QString report();
bool saveReport(QString *path, QString *error);
bool detailedEnabled(bool *enabled, QString *error);
bool detailedCaptureEnabled();
bool detailedPaused();
bool setDetailedPaused(bool paused);
bool setDetailedEnabled(bool enabled, QString *error);
bool clearCurrentLog(QString *error);
bool detailedReport(QString *text, QString *error);
// Newest-first window of manager log lines containing query (case-insensitive).
bool recentLines(const QString &query, int maxLines, QString *text, bool *more, QString *error);
QString overlayText();
bool saveDetailedReport(QString *path, QString *error, bool *partial = nullptr,
                        QString *cleanupWarning = nullptr);
bool clearSavedLogs(int &removed, bool includeExports = true);
bool startCoreChannel(QString *error);
void sendCoreLine(int level, const char *line);
bool startCollector(QString *error);
bool startForwarding(QString *error);
bool startStandaloneSnapshots(const QString &sharedRoot, const QString &applicationId, QString *error);
bool setStandaloneSnapshotRoot(const QString &sharedRoot, QString *error, bool manageCaptureState = false);
bool flushStandaloneSnapshots();
QString standaloneSnapshotError();
bool startPersistence(const QString &privateRoot, QString *error);
QString persistenceError();
bool startStandaloneDiagnosticFile(QString *path, QString *error);
QString standaloneDiagnosticFileError();
}

#endif
