#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_SYSTEM_CLIPBOARD_HOST_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_SYSTEM_CLIPBOARD_HOST_H

#include "../core/include/megler.h"

#include <QObject>
#include <QMutex>
#include <QString>

class SystemClipboardHost : public QObject
{
    Q_OBJECT
public:
    static void attach(megler_keyboard_host *host);

private:
    static SystemClipboardHost *instance();
    static void MEGLER_CB writeClipboard(void *user, const uint16_t *text, int length);
    static void MEGLER_CB readClipboard(void *user, megler_clipboard_result result, void *context);

private slots:
    void setClipboardText(const QString &text);
    void readClipboardText();

private:
    QMutex m_readMutex;
    QString m_readText;
};

#endif
