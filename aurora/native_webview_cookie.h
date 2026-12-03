#ifndef ANDROID_COMPATIBILITY_LAYER_NATIVE_WEBVIEW_COOKIE_H
#define ANDROID_COMPATIBILITY_LAYER_NATIVE_WEBVIEW_COOKIE_H

#include <QDateTime>
#include <QString>
#include <QUrl>

struct NativeWebViewCookie
{
    QString name;
    QString value;
    QString domain;
    QString path;
    QDateTime expires;
    bool hasExpires = false;
    bool secure = false;
    bool httpOnly = false;
    int sameSite = 0;
    int priority = 0;
};

bool parseNativeWebViewCookie(const QString &url, const QString &setCookie,
                              NativeWebViewCookie *cookie);

#endif
