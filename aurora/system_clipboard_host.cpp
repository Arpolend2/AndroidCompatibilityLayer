#include "system_clipboard_host.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QMetaObject>
#include <QThread>

SystemClipboardHost *SystemClipboardHost::instance()
{
    static SystemClipboardHost *host = new SystemClipboardHost;
    return host;
}

void SystemClipboardHost::attach(megler_keyboard_host *host)
{
    if (!host) return;
    instance();
    host->write_clipboard = writeClipboard;
    host->read_clipboard = readClipboard;
}

void MEGLER_CB SystemClipboardHost::writeClipboard(void *user, const uint16_t *text, int length)
{
    Q_UNUSED(user);
    if (length < 0 || (length > 0 && !text)) {
        qWarning("Android clipboard write rejected: invalid UTF-16 text");
        return;
    }

    const QString value = length ? QString::fromUtf16(reinterpret_cast<const ushort *>(text), length) : QString();
    SystemClipboardHost *host = instance();
    if (QThread::currentThread() == host->thread()) {
        host->setClipboardText(value);
    } else if (!QMetaObject::invokeMethod(host, "setClipboardText", Qt::BlockingQueuedConnection,
                                          Q_ARG(QString, value))) {
        qWarning("Android clipboard write could not reach the GUI thread");
    }
}

void MEGLER_CB SystemClipboardHost::readClipboard(void *user, megler_clipboard_result result, void *context)
{
    Q_UNUSED(user);
    if (!result) return;

    SystemClipboardHost *host = instance();
    QString value;
    {
        QMutexLocker locker(&host->m_readMutex);
        host->m_readText.clear();
        if (QThread::currentThread() == host->thread()) {
            host->readClipboardText();
        } else if (!QMetaObject::invokeMethod(host, "readClipboardText", Qt::BlockingQueuedConnection)) {
            qWarning("Android clipboard read could not reach the GUI thread");
            return;
        }
        value = host->m_readText;
    }

    result(context, reinterpret_cast<const uint16_t *>(value.utf16()), value.size());
}

void SystemClipboardHost::setClipboardText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
}

void SystemClipboardHost::readClipboardText()
{
    m_readText = QGuiApplication::clipboard()->text(QClipboard::Clipboard);
}
