#pragma once

#include <KFileItem>

#include <QDate>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QString>
#include <QStringList>

// A typed search, split into the plain words the worker matches on and the
// Win7-style filters the window itself applies to whatever comes back:
//
//     report kind:image ext:png size:>2MB date:week
//
// Everything before the first colon-shaped token is the term; the filters
// are recognised anywhere in the text, so "kind:image report" works too.
// Unrecognised key:value tokens stay part of the term rather than being
// dropped on the floor
struct SearchQuery {
    QString term;
    QString extension;    // lower case, no dot; empty for none
    QString kind;         // image, audio, video, document or folder; empty for any
    qint64 minSize = -1;  // bytes, honouring > >= < <= = as typed
    qint64 maxSize = -1;
    int modifiedDays = -1;  // modified within this many days; 0 is today only

    bool hasFilters() const
    {
        return !extension.isEmpty() || !kind.isEmpty() || minSize >= 0
            || maxSize >= 0 || modifiedDays >= 0;
    }

    bool isEmpty() const { return term.isEmpty() && !hasFilters(); }

    bool matches(const KFileItem &item) const
    {
        if (!extension.isEmpty()) {
            if (item.isDir())
                return false;
            const QString suffix = QFileInfo(item.name()).suffix().toLower();
            if (suffix != extension)
                return false;
        }

        if (!kind.isEmpty()) {
            if (kind == QLatin1String("folder")) {
                if (!item.isDir())
                    return false;
            } else if (item.isDir()) {
                return false;
            } else if (kind == QLatin1String("document")) {
                static const QStringList documentTypes = {
                    QStringLiteral("application/pdf"),
                    QStringLiteral("application/msword"),
                    QStringLiteral("application/rtf"),
                    QStringLiteral("application/epub+zip"),
                };
                const QString mime = item.mimetype();
                const bool office = mime.startsWith(QLatin1String("application/vnd."))
                    || mime.startsWith(QLatin1String("application/vnd.ms"));
                if (!mime.startsWith(QLatin1String("text/"))
                    && !office && !documentTypes.contains(mime))
                    return false;
            } else {
                const QString prefix = kind == QLatin1String("image")
                    ? QStringLiteral("image/")
                    : kind == QLatin1String("audio") ? QStringLiteral("audio/")
                                                     : QStringLiteral("video/");
                if (!item.mimetype().startsWith(prefix))
                    return false;
            }
        }

        if (minSize >= 0 && item.size() < minSize)
            return false;
        if (maxSize >= 0 && item.size() > maxSize)
            return false;

        if (modifiedDays >= 0) {
            const QDate when = item.time(KFileItem::ModificationTime).date();
            if (!when.isValid())
                return false;
            const int days = when.daysTo(QDate::currentDate());
            if (days < 0 || days > modifiedDays)
                return false;
        }
        return true;
    }
};

namespace SearchQueryParser {

// "10MB", "2kb", "3GB", "512" into bytes, -1 when it does not parse
inline qint64 parseSize(const QString &text)
{
    QString number = text;
    qint64 factor = 1;
    const auto stripUnit = [&number, &factor](const char *unit, qint64 bytes) {
        if (number.toUpper().endsWith(QLatin1String(unit), Qt::CaseInsensitive)) {
            number.chop(qstrlen(unit));
            factor = bytes;
            return true;
        }
        return false;
    };
    // Longest first so "KB" is not eaten by the "B" case
    if (!stripUnit("KB", 1024))
        stripUnit("MB", 1024 * 1024);
    stripUnit("GB", 1024ll * 1024 * 1024);
    stripUnit("TB", 1024ll * 1024 * 1024 * 1024);
    stripUnit("B", 1);

    bool ok = false;
    const double value = number.toDouble(&ok);
    return ok && value >= 0 ? qint64(value * double(factor)) : -1;
}

inline SearchQuery parse(const QString &text)
{
    SearchQuery query;
    QStringList words;

    const QStringList tokens = text.simplified().split(QLatin1Char(' '),
                                                       Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        const int colon = token.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            words << token;
            continue;
        }
        const QString key = token.left(colon).toLower();
        QString value = token.mid(colon + 1);

        if (key == QLatin1String("ext") || key == QLatin1String("type")) {
            if (value.startsWith(QLatin1Char('.')))
                value.remove(0, 1);
            if (!value.isEmpty())
                query.extension = value.toLower();
        } else if (key == QLatin1String("kind")) {
            value = value.toLower();
            if (value == QLatin1String("doc"))
                value = QStringLiteral("document");
            if (value == QLatin1String("folders"))
                value = QStringLiteral("folder");
            if (value == QLatin1String("image") || value == QLatin1String("audio")
                || value == QLatin1String("video") || value == QLatin1String("document")
                || value == QLatin1String("folder"))
                query.kind = value;
            else
                words << token;
        } else if (key == QLatin1String("size")) {
            QString comparison;
            if (value.startsWith(QLatin1String(">=")) || value.startsWith(QLatin1String("<="))
                || value.startsWith(QLatin1Char('>')) || value.startsWith(QLatin1Char('<'))
                || value.startsWith(QLatin1Char('='))) {
                const int opLength = value.at(1) == QLatin1Char('=') ? 2 : 1;
                comparison = value.left(opLength);
                value = value.mid(opLength);
            }
            const qint64 bytes = parseSize(value);
            if (bytes < 0) {
                words << token;
                continue;
            }
            if (comparison == QLatin1String("<"))
                query.maxSize = bytes - 1;
            else if (comparison == QLatin1String("<=") || comparison == QLatin1String("="))
                query.maxSize = bytes;
            else
                query.minSize = bytes;
            if (comparison == QLatin1String(">"))
                query.minSize = bytes + 1;
            if (comparison == QLatin1String("="))
                query.minSize = bytes;
        } else if (key == QLatin1String("date")) {
            value = value.toLower();
            int days = -1;
            if (value == QLatin1String("today"))
                days = 0;
            else if (value == QLatin1String("yesterday"))
                days = 1;
            else if (value == QLatin1String("week"))
                days = 7;
            else if (value == QLatin1String("month"))
                days = 31;
            else if (value == QLatin1String("year"))
                days = 366;
            else if (value.endsWith(QLatin1Char('d'))) {
                bool ok = false;
                const int parsed = value.left(value.length() - 1).toInt(&ok);
                if (ok && parsed >= 0)
                    days = parsed;
            }
            if (days >= 0)
                query.modifiedDays = days;
            else
                words << token;
        } else {
            words << token;
        }
    }

    query.term = words.join(QLatin1Char(' '));
    return query;
}

} // namespace SearchQueryParser
