#ifndef ACL_STANDALONE_RPM_VERSION_H
#define ACL_STANDALONE_RPM_VERSION_H

#include <QByteArray>
#include <QRegularExpression>
#include <QString>

namespace StandaloneRpmVersion {

inline bool fromApk(const QString &name, quint32 code, QByteArray *version, QByteArray *release)
{
    QString normalized = name.trimmed();
    normalized.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._+~]+")), QStringLiteral("."));
    normalized.remove(QRegularExpression(QStringLiteral("^[^A-Za-z0-9]+")));
    normalized.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9]+$")));
    if (normalized.isEmpty()) normalized = QString::number(code);
    if (normalized.size() > 128) return false;
    *version = normalized.toLatin1();
    *release = QByteArray::number(code);
    return true;
}

inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// RPM's version comparison for the characters accepted in our version markers.
inline int compareComponent(const QByteArray &left, const QByteArray &right)
{
    int a = 0, b = 0;
    while (a < left.size() || b < right.size()) {
        while (a < left.size() && !digit(left[a]) && !alpha(left[a]) && left[a] != '~') ++a;
        while (b < right.size() && !digit(right[b]) && !alpha(right[b]) && right[b] != '~') ++b;
        const bool atilde = a < left.size() && left[a] == '~';
        const bool btilde = b < right.size() && right[b] == '~';
        if (atilde != btilde) return atilde ? -1 : 1;
        if (atilde) { ++a; ++b; continue; }
        if (a == left.size() || b == right.size()) break;
        const bool numeric = digit(left[a]);
        if (numeric != digit(right[b])) return numeric ? 1 : -1;
        int ae = a, be = b;
        while (ae < left.size() && (numeric ? digit(left[ae]) : alpha(left[ae]))) ++ae;
        while (be < right.size() && (numeric ? digit(right[be]) : alpha(right[be]))) ++be;
        if (numeric) {
            while (a < ae && left[a] == '0') ++a;
            while (b < be && right[b] == '0') ++b;
            if (ae - a != be - b) return ae - a > be - b ? 1 : -1;
        }
        const QByteArray one = left.mid(a, ae - a), two = right.mid(b, be - b);
        if (one != two) return one > two ? 1 : -1;
        a = ae;
        b = be;
    }
    return a < left.size() ? 1 : b < right.size() ? -1 : 0;
}

inline int compare(const QByteArray &leftVersion, const QByteArray &leftRelease,
                   const QByteArray &rightVersion, const QByteArray &rightRelease)
{
    const int version = compareComponent(leftVersion, rightVersion);
    return version ? version : compareComponent(leftRelease, rightRelease);
}

}
#endif
