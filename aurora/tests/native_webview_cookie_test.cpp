#include "../native_webview_cookie.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>

static void check(bool condition, const char *message)
{
    if (!condition) qFatal("%s", message);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    NativeWebViewCookie cookie;
    check(parseNativeWebViewCookie(QStringLiteral("https://example.com/account/page"),
            QStringLiteral("sid=abc; Domain=example.com; HttpOnly; Secure; SameSite=None; Priority=High; Max-Age=60"),
            &cookie), "valid Set-Cookie rejected");
    check(cookie.name == QLatin1String("sid") && cookie.value == QLatin1String("abc")
            && cookie.domain == QLatin1String(".example.com") && cookie.path == QLatin1String("/account")
            && cookie.secure && cookie.httpOnly && cookie.sameSite == 1 && cookie.priority == 1
            && cookie.hasExpires, "Set-Cookie attributes were not preserved");
    const qint64 remaining = cookie.expires.toMSecsSinceEpoch() - QDateTime::currentMSecsSinceEpoch();
    check(remaining > 0 && remaining <= 60000, "Max-Age expiration is invalid");

    check(parseNativeWebViewCookie(QStringLiteral("http://example.com/a/b"),
            QStringLiteral("id=value; Expires=Wed, 21 Oct 2030 07:28:00 GMT; SameSite=Lax"), &cookie),
            "Expires cookie rejected");
    check(cookie.path == QLatin1String("/a") && cookie.sameSite == 2 && cookie.hasExpires
            && cookie.expires.date().year() == 2030, "Expires or default path was not parsed");
    check(parseNativeWebViewCookie(QStringLiteral("https://example.com/"),
            QStringLiteral("  plain=value"), &cookie)
            && cookie.name == QLatin1String("plain") && cookie.priority == 0,
            "leading whitespace or default priority was not handled");

    check(!parseNativeWebViewCookie(QStringLiteral("file:///tmp/page"), QStringLiteral("sid=x"), &cookie),
            "non-HTTP URL accepted");
    check(!parseNativeWebViewCookie(QStringLiteral("https://example.com"), QStringLiteral("sid=x\r\nInjected: y"), &cookie),
            "header injection accepted");
    check(!parseNativeWebViewCookie(QStringLiteral("https://example.com"), QStringLiteral("sid=x; Partitioned"), &cookie),
            "unsupported partitioned cookie accepted");
    check(!parseNativeWebViewCookie(QStringLiteral("https://user@example.com"), QStringLiteral("sid=x"), &cookie),
            "URL with user information accepted");
    qInfo("Native WebView cookie parser: attributes and validation OK");
    return 0;
}
