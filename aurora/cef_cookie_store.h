#ifndef ANDROID_COMPATIBILITY_LAYER_CEF_COOKIE_STORE_H
#define ANDROID_COMPATIBILITY_LAYER_CEF_COOKIE_STORE_H

#include <QString>
#include <QJsonObject>

#include <functional>

bool setGlobalCefCookie(const QString &url, const QString &setCookie,
                        const std::function<void(bool)> &completion);
void requestGlobalCefCookies(const QJsonObject &request,
                            const std::function<void(const QJsonObject &)> &completion);
// GUI thread only. Waits briefly for CEF's global cookie store before dispatching profile operations.
void requestGlobalCefCookiesAfterStartup(const QJsonObject &request,
                                        const std::function<void(const QJsonObject &)> &completion);
using NativeWebViewProfileHandler = void (*)(const QJsonObject &,
                                            const std::function<void(const QJsonObject &)> &);
inline NativeWebViewProfileHandler &nativeWebViewProfileHandler()
{
    static NativeWebViewProfileHandler handler = nullptr;
    return handler;
}

#endif
