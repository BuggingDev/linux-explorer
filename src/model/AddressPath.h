#pragma once

#include <QDir>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace AddressPath {

// Quotes whole or in part: a path typed with spaces may quote one segment
// of it, as in "/home/a b"/notes.txt. Double quotes delimit a segment
// wherever they stand; a single-quoted whole string is unwrapped too, but
// an apostrophe inside a name is left alone.
inline QString unquote(const QString &input)
{
    QString text = input.trimmed();
    if (text.size() >= 2 && text.front() == text.back()
        && text.front() == QLatin1Char('\''))
        text = text.mid(1, text.size() - 2);

    QString out;
    out.reserve(text.size());
    bool quoted = false;
    for (const QChar ch : text) {
        if (ch == QLatin1Char('"')) {
            quoted = !quoted;
            continue;
        }
        out += ch;
    }
    return out;
}

inline bool isWindows(const QString &text)
{
    return text.startsWith(QLatin1String("\\\\"))
        || (text.size() >= 3 && text.at(0).isLetter() && text.at(1) == QLatin1Char(':')
            && (text.at(2) == QLatin1Char('\\') || text.at(2) == QLatin1Char('/')));
}

// The home directory of the named user, or empty where there is none
inline QString homeForUser(const QString &user)
{
    if (user.isEmpty())
        return QDir::homePath();
    if (::passwd *entry = ::getpwnam(user.toUtf8().constData()))
        return QString::fromUtf8(entry->pw_dir);
    return {};
}

inline QUrl resolve(QString text, const QUrl &current)
{
    if (text.isEmpty())
        return {};
    if (text.startsWith(QLatin1Char('~'))) {
        const int slash = text.indexOf(QLatin1Char('/'));
        const QString user = slash < 0 ? text.mid(1) : text.mid(1, slash - 1);
        const QString home = homeForUser(user);
        if (home.isEmpty())
            return {};
        text.replace(0, slash < 0 ? text.size() : slash, home);
    }
    if (QDir::isAbsolutePath(text))
        return QUrl::fromLocalFile(QDir::cleanPath(text));
    const QString base = current.isLocalFile() ? current.toLocalFile() : QDir::homePath();
    return QUrl::fromUserInput(text, base, QUrl::AssumeLocalFile);
}

} // namespace AddressPath
