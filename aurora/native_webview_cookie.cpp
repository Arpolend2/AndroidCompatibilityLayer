#include "native_webview_cookie.h"

#include <QDateTime>
#include <QStringList>

namespace {

bool isToken(const QString &value)
{
    if (value.isEmpty()) return false;
    for (QChar ch : value) {
        const ushort c = ch.unicode();
        const bool alphaNumeric = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                || (c >= 'A' && c <= 'Z');
        if (!alphaNumeric && QStringLiteral("!#$%&'*+-.^_`|~").indexOf(ch) < 0)
            return false;
    }
    return true;
}

bool validCookieValue(const QString &value)
{
    if (value.isEmpty()) return true;
    const bool quoted = value.size() >= 2 && value.at(0) == QLatin1Char('"')
            && value.at(value.size() - 1) == QLatin1Char('"');
    const int first = quoted ? 1 : 0;
    const int last = quoted ? value.size() - 1 : value.size();
    for (int i = first; i < last; ++i) {
        const ushort c = value.at(i).unicode();
        if (c < 0x21 || c > 0x7e || c == '"' || c == ',' || c == ';' || c == '\\')
            return false;
    }
    return !value.contains(QLatin1Char('\r')) && !value.contains(QLatin1Char('\n'));
}

QString defaultCookiePath(const QUrl &url)
{
    const QString path = url.path();
    if (path.isEmpty() || path == QLatin1String("/") || !path.startsWith(QLatin1Char('/')))
        return QStringLiteral("/");
    const int lastSlash = path.lastIndexOf(QLatin1Char('/'));
    return lastSlash <= 0 ? QStringLiteral("/") : path.left(lastSlash);
}

QDateTime fromMaxAge(qint64 seconds)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (seconds <= 0) return QDateTime::fromMSecsSinceEpoch(now - 1, Qt::UTC);
    // Chromium clamps cookie expiration to 400 days.
    const qint64 maxCookieAge = 400LL * 24 * 60 * 60;
    return QDateTime::fromMSecsSinceEpoch(now + qMin(seconds, maxCookieAge) * 1000, Qt::UTC);
}

}

bool parseNativeWebViewCookie(const QString &urlText, const QString &setCookie,
                              NativeWebViewCookie *cookie)
{
    if (!cookie || setCookie.isEmpty() || setCookie.contains(QLatin1Char('\r'))
            || setCookie.contains(QLatin1Char('\n')))
        return false;

    const QUrl url(urlText, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != QLatin1String("http")
            && url.scheme() != QLatin1String("https")) || url.host().isEmpty()
            || !url.userInfo().isEmpty())
        return false;

    const QStringList parts = setCookie.split(QLatin1Char(';'));
    const QString pair = parts.isEmpty() ? QString() : parts.first().trimmed();
    const int separator = pair.indexOf(QLatin1Char('='));
    if (separator <= 0) return false;

    NativeWebViewCookie parsed;
    parsed.name = pair.left(separator).trimmed();
    parsed.value = pair.mid(separator + 1).trimmed();
    if (!isToken(parsed.name) || !validCookieValue(parsed.value))
        return false;
    parsed.path = defaultCookiePath(url);

    bool hasMaxAge = false;
    qint64 maxAge = 0;
    for (int i = 1; i < parts.size(); ++i) {
        const QString attribute = parts.at(i).trimmed();
        if (attribute.isEmpty()) continue;
        const int equals = attribute.indexOf(QLatin1Char('='));
        const QString name = (equals < 0 ? attribute : attribute.left(equals)).trimmed().toLower();
        const QString value = equals < 0 ? QString() : attribute.mid(equals + 1).trimmed();
        if (name == QLatin1String("secure")) parsed.secure = true;
        else if (name == QLatin1String("httponly")) parsed.httpOnly = true;
        else if (name == QLatin1String("domain")) {
            if (value.isEmpty()) return false;
            parsed.domain = value.startsWith(QLatin1Char('.')) ? value : QLatin1Char('.') + value;
        } else if (name == QLatin1String("path")) {
            if (value.startsWith(QLatin1Char('/'))) parsed.path = value;
        } else if (name == QLatin1String("expires")) {
            const QDateTime expires = QDateTime::fromString(value, Qt::RFC2822Date);
            if (expires.isValid()) {
                parsed.expires = expires.toUTC();
                parsed.hasExpires = true;
            }
        } else if (name == QLatin1String("max-age")) {
            bool ok = false;
            const qint64 parsedAge = value.toLongLong(&ok);
            if (ok) {
                hasMaxAge = true;
                maxAge = parsedAge;
            }
        } else if (name == QLatin1String("samesite")) {
            if (value.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0) parsed.sameSite = 1;
            else if (value.compare(QLatin1String("lax"), Qt::CaseInsensitive) == 0) parsed.sameSite = 2;
            else if (value.compare(QLatin1String("strict"), Qt::CaseInsensitive) == 0) parsed.sameSite = 3;
        } else if (name == QLatin1String("priority")) {
            if (value.compare(QLatin1String("low"), Qt::CaseInsensitive) == 0) parsed.priority = -1;
            else if (value.compare(QLatin1String("high"), Qt::CaseInsensitive) == 0) parsed.priority = 1;
        } else if (name == QLatin1String("partitioned")) {
            return false;
        }
    }
    if (hasMaxAge) {
        parsed.expires = fromMaxAge(maxAge);
        parsed.hasExpires = true;
    }
    *cookie = parsed;
    return true;
}
